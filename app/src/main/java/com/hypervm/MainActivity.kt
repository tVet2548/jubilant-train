package com.hypervm

import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.os.Bundle
import android.widget.Toast
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.FileProvider
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import com.hypervm.model.AppLanguage
import com.hypervm.model.AppRoute
import com.hypervm.ui.HyperVmViewModel
import com.hypervm.ui.screens.DashboardScreen
import com.hypervm.ui.screens.OnboardingScreen
import com.hypervm.ui.screens.SettingsScreen
import com.hypervm.ui.screens.VmRunnerScreen
import com.hypervm.ui.theme.HyperVmTheme
import com.hypervm.ui.theme.LocalAppResources
import java.io.File
import java.util.Locale

class MainActivity : AppCompatActivity() {

    private val viewModel: HyperVmViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        handleIntent(intent)

        setContent {
            val route by viewModel.route.collectAsState()
            val settings by viewModel.settings.collectAsState()
            val vms by viewModel.vms.collectAsState()
            val activeVm by viewModel.activeVm.collectAsState()
            val hostResources by viewModel.hostResources.collectAsState()
            val importState by viewModel.importState.collectAsState()
            val gappsState by viewModel.gappsState.collectAsState()
            val explorerState by viewModel.explorerState.collectAsState()
            val toastMsg by viewModel.toastMessage.collectAsState()
            val bootLogPath by viewModel.bootLogPath.collectAsState()
            val bootLogText by viewModel.bootLogText.collectAsState()
            val showBootErrorBanner by viewModel.showBootErrorBanner.collectAsState()
            val guestFramesReady by viewModel.guestFramesReady.collectAsState()
            val vmUptimeSec by viewModel.vmUptimeSec.collectAsState()

            val localizedContext = remember(settings.language) {
                createLocalizedContext(this, settings.language)
            }

            LaunchedEffect(toastMsg) {
                if (toastMsg != null) {
                    Toast.makeText(this@MainActivity, toastMsg, Toast.LENGTH_SHORT).show()
                    viewModel.clearToast()
                }
            }

            CompositionLocalProvider(LocalAppResources provides localizedContext.resources) {
                HyperVmTheme(darkMode = settings.darkMode) {
                    when (route) {
                        AppRoute.ONBOARDING -> OnboardingScreen(
                            darkMode = settings.darkMode,
                            currentLanguage = settings.language,
                            hostResources = hostResources,
                            importState = importState,
                            onSelectLanguage = { viewModel.setLanguage(it) },
                            onRefreshPermissions = { viewModel.refreshHostResources() },
                            onPickRomUri = { viewModel.importLocalRom(it) },
                            onFinish = { viewModel.completeOnboarding() }
                        )

                        AppRoute.DASHBOARD -> DashboardScreen(
                            darkMode = settings.darkMode,
                            hostResources = hostResources,
                            vms = vms,
                            importState = importState,
                            gappsState = gappsState,
                            explorerState = explorerState,
                            onToggleDarkMode = { viewModel.toggleDarkMode() },
                            onOpenSettings = { viewModel.navigate(AppRoute.SETTINGS) },
                            onImportRomUri = { viewModel.importLocalRom(it) },
                            onStartVm = { viewModel.startVm(it) },
                            onCloneVm = { vm ->
                                viewModel.cloneVm(vm) { name ->
                                    viewModel.showToast(localizedContext.getString(R.string.msg_vm_cloned, name))
                                }
                            },
                            onDeleteVm = { vm ->
                                viewModel.deleteVm(vm) { name ->
                                    viewModel.showToast(localizedContext.getString(R.string.msg_vm_deleted, name))
                                }
                            },
                            onInstallApkForVm = { vm, uri ->
                                viewModel.installApkIntoVm(vm, uri)
                            },
                            onOpenContainerExplorer = { vm ->
                                viewModel.openContainerExplorer(vm)
                            },
                            onNavigateExplorer = { relPath ->
                                viewModel.navigateContainerExplorer(relPath)
                            },
                            onNavigateExplorerUp = {
                                viewModel.navigateContainerExplorerUp()
                            },
                            onImportExplorerFile = { uri ->
                                viewModel.importFileIntoContainer(uri)
                            },
                            onDeleteExplorerEntry = { entry ->
                                viewModel.deleteContainerEntry(entry)
                            },
                            onDismissExplorer = {
                                viewModel.closeContainerExplorer()
                            },
                            onOpenMindTheGapps = { vm ->
                                viewModel.openMindTheGappsSheet(vm)
                            },
                            onSelectGappsVm = { vm ->
                                viewModel.selectMindTheGappsVm(vm)
                            },
                            onSelectGappsTarget = { target ->
                                viewModel.selectMindTheGappsTarget(target)
                            },
                            onDownloadAndModGapps = { downloadOnly ->
                                viewModel.downloadAndModMindTheGapps(downloadOnly)
                            },
                            onImportLocalGappsZip = { uri ->
                                viewModel.importLocalZipAndModMindTheGapps(uri)
                            },
                            onDismissGappsSheet = {
                                viewModel.closeMindTheGappsSheet()
                            }
                        )

                        AppRoute.VM_RUNNER -> {
                            val running = activeVm
                            if (running != null) {
                                VmRunnerScreen(
                                    vm = running,
                                    settings = settings,
                                    guestFramesReady = guestFramesReady,
                                    vmUptimeSec = vmUptimeSec,
                                    showBootErrorBanner = showBootErrorBanner,
                                    bootLogPath = bootLogPath,
                                    bootLogText = bootLogText,
                                    onRefreshBootLog = { viewModel.refreshBootLog() },
                                    onCopyBootLogToast = {
                                        viewModel.showToast(localizedContext.getString(R.string.msg_log_copied))
                                    },
                                    onShareBootLog = {
                                        viewModel.exportAndShareBootLog(this@MainActivity) { chooser ->
                                            runOnUiThread {
                                                runCatching { startActivity(chooser) }
                                            }
                                        }
                                    },
                                    onCaptureScreenshot = {
                                        viewModel.captureScreenshot { path ->
                                            if (path == null) {
                                                viewModel.showToast(localizedContext.getString(R.string.msg_screenshot_failed))
                                            } else {
                                                viewModel.showToast(localizedContext.getString(R.string.msg_screenshot_saved, path))
                                                runOnUiThread {
                                                    val uri = FileProvider.getUriForFile(
                                                        this@MainActivity, "${packageName}.fileprovider", File(path)
                                                    )
                                                    val share = Intent(Intent.ACTION_SEND).apply {
                                                        type = "image/png"
                                                        putExtra(Intent.EXTRA_STREAM, uri)
                                                        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                                                    }
                                                    startActivity(Intent.createChooser(share, null))
                                                }
                                            }
                                        }
                                    },
                                    onPushOrInstallUri = { uri ->
                                        viewModel.pushFileOrInstallApk(uri) { name, isApk ->
                                            val res = if (isApk) R.string.msg_apk_installed else R.string.msg_file_pushed
                                            viewModel.showToast(localizedContext.getString(res, name))
                                        }
                                    },
                                    onFloatingWindow = { viewModel.enterFloatingWindow() },
                                    onPowerOff = { viewModel.stopActiveVm() }
                                )
                            } else {
                                viewModel.navigate(AppRoute.DASHBOARD)
                            }
                        }

                        AppRoute.SETTINGS -> SettingsScreen(
                            settings = settings,
                            onUpdateSettings = { viewModel.updateSettings(it) },
                            onBack = { viewModel.navigate(AppRoute.DASHBOARD) }
                        )
                    }
                }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        handleIntent(intent)
    }

    private fun handleIntent(intent: Intent?) {
        if (intent?.getBooleanExtra("open_vm_runner", false) == true &&
            viewModel.activeVm.value != null
        ) {
            viewModel.navigate(AppRoute.VM_RUNNER)
        }
    }

    private fun createLocalizedContext(base: Context, lang: AppLanguage): Context {
        val locale = Locale(lang.code)
        Locale.setDefault(locale)
        val config = Configuration(base.resources.configuration)
        config.setLocale(locale)
        return base.createConfigurationContext(config)
    }
}
