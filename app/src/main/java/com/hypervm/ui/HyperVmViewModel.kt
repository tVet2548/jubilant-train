package com.hypervm.ui

import android.app.Application
import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import android.provider.Settings
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.hypervm.R
import com.hypervm.core.ApkInstaller
import com.hypervm.core.ContainerEntry
import com.hypervm.core.MindTheGappsManager
import com.hypervm.core.NativeEngine
import com.hypervm.core.RomExtractor
import com.hypervm.core.SafeFs
import com.hypervm.core.StorageManager
import com.hypervm.data.VmRepository
import com.hypervm.model.AppLanguage
import com.hypervm.model.AppRoute
import com.hypervm.model.ContainerExplorerUiState
import com.hypervm.model.GappsModUiState
import com.hypervm.model.HostResources
import com.hypervm.model.MindTheGappsTarget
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

    private val _gappsState = MutableStateFlow(GappsModUiState())
    val gappsState: StateFlow<GappsModUiState> = _gappsState.asStateFlow()

    private val _explorerState = MutableStateFlow(ContainerExplorerUiState())
    val explorerState: StateFlow<ContainerExplorerUiState> = _explorerState.asStateFlow()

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

    private fun localizedResources(): android.content.res.Resources {
        val app = getApplication<Application>()
        val locale = Locale(_settings.value.language.code)
        val cfg = Configuration(app.resources.configuration).apply { setLocale(locale) }
        return app.createConfigurationContext(cfg).resources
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
        val storageManager = StorageManager(app)
        val cfg = _settings.value
        val nativeDir = app.applicationInfo.nativeLibraryDir

        viewModelScope.launch(Dispatchers.IO) {
            _showBootErrorBanner.value = false
            bootStartElapsedMs = System.currentTimeMillis()
            val rootfsDir = File(vm.rootfsPath)
            if (!storageManager.isValidVmRootfs(rootfsDir, allowLegacyVmRoots = true)) {
                _activeVm.value = vm.copy(isRunning = false)
                _showBootErrorBanner.value = true
                _bootLogText.value = "Refused boot: VM rootfs is outside ${storageManager.getRootDirectoryPath()}"
                _route.value = AppRoute.VM_RUNNER
                return@launch
            }
            runCatching {
                RomExtractor.ensureRootfsUnpacked(rootfsDir)
            }
            val started = NativeEngine.nativeStartVm(
                vm.id,
                vm.rootfsPath,
                storageManager.getLogsDirectory().absolutePath,
                nativeDir,
                cfg.cpuCores,
                cfg.ramMb,
                cfg.antiLagSwap,
                cfg.resolution.width,
                cfg.resolution.height,
                cfg.targetFps,
                cfg.guestRootEnabled,
                cfg.spoofModel,
                cfg.shareWifi,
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
            val app = getApplication<Application>()
            val storage = StorageManager(app)
            val path = NativeEngine.nativeGetBootLogPath()
            _bootLogPath.value = path
            var text = NativeEngine.nativeReadBootLog()
            if (text.isBlank() && path.isNotBlank()) {
                val f = File(path)
                val allowedLogRoots = listOf(storage.getLogsDirectory(), storage.getRootDirectory())
                if (SafeFs.isConfinedChild(f, allowedLogRoots) && f.exists() && f.canRead()) {
                    text = runCatching { f.readText() }.getOrDefault("")
                }
            }
            _bootLogText.value = text
        }
    }

    fun exportAndShareBootLog(context: android.content.Context, onPrepared: (Intent) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            val storage = StorageManager(context)
            val rawVmId = _activeVm.value?.id ?: "unknown"
            val vmId = rawVmId.replace(Regex("[^A-Za-z0-9._-]"), "_").ifBlank { "unknown" }
            val nativePath = NativeEngine.nativeGetBootLogPath()
            val allowedLogRoots = listOf(storage.getLogsDirectory(), storage.getRootDirectory())
            val content = NativeEngine.nativeReadBootLog().ifBlank {
                val logFile = if (nativePath.isNotBlank()) File(nativePath) else null
                if (logFile != null && SafeFs.isConfinedChild(logFile, allowedLogRoots)) {
                    runCatching { logFile.readText() }.getOrDefault("")
                } else {
                    ""
                }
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
            _toastMessage.value = localizedResources().getString(R.string.msg_overlay_required)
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
            runCatching {
                repo.cloneVm(vm)
            }.onSuccess {
                _vms.value = repo.loadVms()
                onDone(vm.name)
            }.onFailure { err ->
                _toastMessage.value = err.message ?: "Clone failed"
            }
        }
    }

    fun deleteVm(vm: VmInstance, onDone: (String) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                if (_activeVm.value?.id == vm.id) {
                    NativeEngine.nativeStopVm()
                    _activeVm.value = null
                }
                repo.deleteVm(vm)
            }.onSuccess {
                _vms.value = repo.loadVms()
                onDone(vm.name)
            }.onFailure { err ->
                _toastMessage.value = err.message ?: "Delete failed"
            }
        }
    }

    fun captureScreenshot(onSaved: (String) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            val outDir = StorageManager(getApplication()).getScreenshotsDirectory()
            val outFile = File(outDir, "HyperVM_${System.currentTimeMillis()}.ppm")
            if (NativeEngine.nativeCaptureScreenshot(outFile.absolutePath)) {
                onSaved(outFile.absolutePath)
            }
        }
    }

    fun installApkIntoVm(vm: VmInstance, uri: Uri) {
        val app = getApplication<Application>()
        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                val isRunning = _activeVm.value?.id == vm.id
                ApkInstaller.installApkForVm(app, vm, uri, isRunning)
            }.onSuccess { res ->
                val resId = if (res.installedLive) R.string.msg_apk_installed else R.string.msg_apk_queued
                _toastMessage.value = localizedResources().getString(resId, res.appLabel)
            }.onFailure { err ->
                _toastMessage.value = err.message ?: "APK install failed"
            }
        }
    }

    fun pushFileOrInstallApk(uri: Uri, onResult: (String, Boolean) -> Unit) {
        val app = getApplication<Application>()
        viewModelScope.launch(Dispatchers.IO) {
            val active = _activeVm.value
            val displayName = RomExtractor.resolveDisplayName(app, uri)
            if (displayName.lowercase().endsWith(".apk") && active != null) {
                runCatching {
                    ApkInstaller.installApkForVm(app, active, uri, isVmRunning = true)
                }.onSuccess { res ->
                    onResult(res.appLabel, true)
                }.onFailure { err ->
                    _toastMessage.value = err.message ?: "APK install failed"
                }
                return@launch
            }

            val (name, tempFile) = repo.copyUriToTempFile(uri)
            val safeGuestName = name.replace(Regex("[^A-Za-z0-9._-]"), "_").ifBlank { "file" }
            try {
                NativeEngine.nativePushFile(
                    tempFile.absolutePath,
                    "storage/emulated/0/Download/$safeGuestName"
                )
                onResult(safeGuestName, false)
            } finally {
                tempFile.delete()
            }
        }
    }

    fun openMindTheGappsSheet(vm: VmInstance? = null) {
        val chosenVm = vm ?: _vms.value.firstOrNull { !it.hasGapps } ?: _vms.value.firstOrNull()
        val target = if (chosenVm != null) {
            MindTheGappsManager.detectTargetForVm(chosenVm)
        } else {
            MindTheGappsTarget.ANDROID_9
        }
        loadGappsReleasePreview(chosenVm, target)
    }

    fun selectMindTheGappsVm(vm: VmInstance) {
        if (_gappsState.value.isBusy) return
        val target = MindTheGappsManager.detectTargetForVm(vm)
        loadGappsReleasePreview(vm, target)
    }

    fun selectMindTheGappsTarget(target: MindTheGappsTarget) {
        if (_gappsState.value.isBusy) return
        loadGappsReleasePreview(_gappsState.value.targetVm, target)
    }

    private fun loadGappsReleasePreview(vm: VmInstance?, target: MindTheGappsTarget) {
        val app = getApplication<Application>()
        val cached = MindTheGappsManager.getCachedZip(app, target)
        _gappsState.value = GappsModUiState(
            isVisible = true,
            targetVm = vm,
            selectedTarget = target,
            cachedZipPath = cached?.absolutePath,
            releaseFileName = cached?.name ?: "",
            releaseSizeMb = cached?.let { (it.length() / (1024L * 1024L)).coerceAtLeast(1L) } ?: 0L,
            statusText = localizedResources().getString(R.string.gapps_checking_release)
        )
        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                MindTheGappsManager.fetchLatestReleaseInfo(target)
            }.onSuccess { info ->
                _gappsState.update { cur ->
                    if (!cur.isVisible || cur.selectedTarget != target) cur
                    else cur.copy(
                        releaseFileName = info.assetName,
                        releaseSizeMb = (info.sizeBytes / (1024L * 1024L)).coerceAtLeast(1L),
                        statusText = ""
                    )
                }
            }.onFailure { err ->
                _gappsState.update { cur ->
                    if (!cur.isVisible || cur.selectedTarget != target) cur
                    else cur.copy(
                        statusText = if (cached != null) "" else (err.message ?: "")
                    )
                }
            }
        }
    }

    fun closeMindTheGappsSheet() {
        if (_gappsState.value.isBusy) return
        _gappsState.value = GappsModUiState()
    }

    fun downloadAndModMindTheGapps(downloadOnly: Boolean = false) {
        val app = getApplication<Application>()
        val state = _gappsState.value
        if (state.isBusy) return
        val vm = state.targetVm
        if (!downloadOnly && vm == null) {
            _toastMessage.value = localizedResources().getString(R.string.gapps_need_vm_first)
            return
        }

        _gappsState.update {
            it.copy(
                isBusy = true,
                progressPercent = 2,
                errorMessage = null,
                statusText = localizedResources().getString(R.string.gapps_checking_release)
            )
        }

        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                val target = state.selectedTarget
                val cached = MindTheGappsManager.getCachedZip(app, target)
                val zipFile = if (cached != null) {
                    cached
                } else {
                    val info = MindTheGappsManager.fetchLatestReleaseInfo(target)
                    _gappsState.update {
                        it.copy(
                            releaseFileName = info.assetName,
                            releaseSizeMb = (info.sizeBytes / (1024L * 1024L)).coerceAtLeast(1L)
                        )
                    }
                    MindTheGappsManager.downloadPackage(app, info) { pct, dl, tot ->
                        val dlMb = dl / (1024L * 1024L)
                        val totMb = (tot / (1024L * 1024L)).coerceAtLeast(1L)
                        val scaled = if (downloadOnly) pct else (pct / 2)
                        _gappsState.update {
                            it.copy(
                                progressPercent = scaled,
                                statusText = "Đang tải ${info.assetName} ($dlMb / $totMb MB)..."
                            )
                        }
                    }
                }

                _gappsState.update { it.copy(cachedZipPath = zipFile.absolutePath) }

                if (downloadOnly || vm == null) {
                    return@runCatching null
                }

                if (_activeVm.value?.id == vm.id) {
                    NativeEngine.nativeStopVm()
                    _activeVm.value = null
                }

                val patchRes = MindTheGappsManager.patchGappsIntoVmImage(
                    context = app,
                    vm = vm,
                    gappsZip = zipFile,
                    target = target
                ) { pct, step ->
                    _gappsState.update {
                        it.copy(
                            progressPercent = 50 + (pct / 2),
                            statusText = step
                        )
                    }
                }
                repo.markVmGappsInstalled(vm.id, patchRes.updatedSizeMb)
                patchRes
            }.onSuccess { patchRes ->
                _vms.value = repo.loadVms()
                val doneMsg = if (patchRes != null && vm != null) {
                    localizedResources().getString(R.string.msg_gapps_mod_success, vm.name)
                } else {
                    localizedResources().getString(R.string.msg_gapps_downloaded)
                }
                _gappsState.update {
                    it.copy(
                        isBusy = false,
                        progressPercent = 100,
                        statusText = doneMsg,
                        targetVm = _vms.value.firstOrNull { v -> v.id == vm?.id } ?: it.targetVm
                    )
                }
                _toastMessage.value = doneMsg
            }.onFailure { err ->
                _gappsState.update {
                    it.copy(
                        isBusy = false,
                        progressPercent = 0,
                        errorMessage = err.message ?: "MindTheGApps failed"
                    )
                }
            }
        }
    }

    fun importLocalZipAndModMindTheGapps(uri: Uri) {
        val app = getApplication<Application>()
        val state = _gappsState.value
        if (state.isBusy) return
        val vm = state.targetVm ?: run {
            _toastMessage.value = localizedResources().getString(R.string.gapps_need_vm_first)
            return
        }

        _gappsState.update {
            it.copy(
                isBusy = true,
                progressPercent = 10,
                errorMessage = null,
                statusText = localizedResources().getString(R.string.gapps_verifying_local)
            )
        }

        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                val target = state.selectedTarget
                val zipFile = MindTheGappsManager.importLocalZip(app, uri, target)
                _gappsState.update {
                    it.copy(
                        cachedZipPath = zipFile.absolutePath,
                        releaseFileName = zipFile.name
                    )
                }
                if (_activeVm.value?.id == vm.id) {
                    NativeEngine.nativeStopVm()
                    _activeVm.value = null
                }
                val res = MindTheGappsManager.patchGappsIntoVmImage(app, vm, zipFile, target) { pct, step ->
                    _gappsState.update {
                        it.copy(
                            progressPercent = 20 + ((pct * 80) / 100),
                            statusText = step
                        )
                    }
                }
                repo.markVmGappsInstalled(vm.id, res.updatedSizeMb)
                res
            }.onSuccess {
                _vms.value = repo.loadVms()
                val doneMsg = localizedResources().getString(R.string.msg_gapps_mod_success, vm.name)
                _gappsState.update {
                    it.copy(
                        isBusy = false,
                        progressPercent = 100,
                        statusText = doneMsg,
                        targetVm = _vms.value.firstOrNull { v -> v.id == vm.id } ?: it.targetVm
                    )
                }
                _toastMessage.value = doneMsg
            }.onFailure { err ->
                _gappsState.update {
                    it.copy(
                        isBusy = false,
                        progressPercent = 0,
                        errorMessage = err.message ?: "MindTheGApps patch failed"
                    )
                }
            }
        }
    }

    fun openContainerExplorer(vm: VmInstance) {
        loadContainerDirectory(vm, "")
    }

    fun navigateContainerExplorer(relPath: String) {
        val vm = _explorerState.value.vm ?: return
        loadContainerDirectory(vm, relPath)
    }

    fun navigateContainerExplorerUp() {
        val cur = _explorerState.value
        val vm = cur.vm ?: return
        val parent = cur.currentRelPath.trim('/').substringBeforeLast('/', "")
        loadContainerDirectory(vm, parent)
    }

    private fun loadContainerDirectory(vm: VmInstance, relPath: String) {
        _explorerState.value = ContainerExplorerUiState(
            isVisible = true,
            vm = vm,
            currentRelPath = relPath,
            entries = _explorerState.value.entries.takeIf { _explorerState.value.vm?.id == vm.id }.orEmpty(),
            isLoading = true,
            errorMessage = null
        )
        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                repo.listContainerEntries(vm, relPath)
            }.onSuccess { entries ->
                _explorerState.value = ContainerExplorerUiState(
                    isVisible = true,
                    vm = vm,
                    currentRelPath = relPath,
                    entries = entries,
                    isLoading = false,
                    errorMessage = null
                )
            }.onFailure { err ->
                _explorerState.update {
                    it.copy(
                        isLoading = false,
                        errorMessage = err.message ?: "Cannot list container folder"
                    )
                }
            }
        }
    }

    fun importFileIntoContainer(uri: Uri) {
        val state = _explorerState.value
        val vm = state.vm ?: return
        _explorerState.update { it.copy(isLoading = true, errorMessage = null) }
        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                val fileName = repo.importFileIntoContainer(vm, state.currentRelPath, uri)
                val entries = repo.listContainerEntries(vm, state.currentRelPath)
                fileName to entries
            }.onSuccess { (fileName, entries) ->
                _explorerState.update {
                    it.copy(entries = entries, isLoading = false, errorMessage = null)
                }
                _toastMessage.value = localizedResources().getString(R.string.explorer_msg_imported, fileName)
            }.onFailure { err ->
                _explorerState.update {
                    it.copy(isLoading = false, errorMessage = err.message ?: "Import failed")
                }
            }
        }
    }

    fun deleteContainerEntry(entry: ContainerEntry) {
        val state = _explorerState.value
        val vm = state.vm ?: return
        _explorerState.update { it.copy(isLoading = true, errorMessage = null) }
        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                val deleted = repo.deleteContainerEntry(vm, entry.relPath)
                check(deleted) { "Cannot delete entry outside confined HyperVM root" }
                repo.listContainerEntries(vm, state.currentRelPath)
            }.onSuccess { entries ->
                _explorerState.update {
                    it.copy(entries = entries, isLoading = false, errorMessage = null)
                }
                _toastMessage.value = localizedResources().getString(R.string.explorer_msg_deleted, entry.name)
            }.onFailure { err ->
                _explorerState.update {
                    it.copy(isLoading = false, errorMessage = err.message ?: "Delete failed")
                }
            }
        }
    }

    fun closeContainerExplorer() {
        _explorerState.value = ContainerExplorerUiState()
    }

    fun showToast(msg: String) {
        _toastMessage.value = msg
    }

    fun clearToast() {
        _toastMessage.value = null
    }
}
