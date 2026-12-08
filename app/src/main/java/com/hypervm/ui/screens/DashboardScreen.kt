package com.hypervm.ui.screens

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Android
import androidx.compose.material.icons.rounded.ArrowBack
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.DarkMode
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.InsertDriveFile
import androidx.compose.material.icons.rounded.LightMode
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.PhoneAndroid
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material.icons.rounded.UploadFile
import androidx.compose.material.icons.rounded.Wifi
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import com.hypervm.R
import com.hypervm.core.ContainerEntry
import com.hypervm.model.ContainerExplorerUiState
import com.hypervm.model.GappsModUiState
import com.hypervm.model.HostResources
import com.hypervm.model.MindTheGappsTarget
import com.hypervm.model.RomImportState
import com.hypervm.model.VmInstance
import com.hypervm.ui.theme.HyperAmber
import com.hypervm.ui.theme.HyperBlue
import com.hypervm.ui.theme.HyperBlueGradient
import com.hypervm.ui.theme.HyperBlueSoft
import com.hypervm.ui.theme.HyperCyan
import com.hypervm.ui.theme.HyperGlassCard
import com.hypervm.ui.theme.HyperGradientButton
import com.hypervm.ui.theme.HyperGreen
import com.hypervm.ui.theme.HyperIconBadge
import com.hypervm.ui.theme.HyperRed
import com.hypervm.ui.theme.HyperTagBadge
import com.hypervm.ui.theme.HyperViolet
import com.hypervm.ui.theme.str

@Composable
fun DashboardScreen(
    darkMode: Boolean,
    hostResources: HostResources,
    vms: List<VmInstance>,
    importState: RomImportState,
    gappsState: GappsModUiState,
    explorerState: ContainerExplorerUiState,
    onToggleDarkMode: () -> Unit,
    onOpenSettings: () -> Unit,
    onImportRomUri: (Uri) -> Unit,
    onStartVm: (VmInstance) -> Unit,
    onCloneVm: (VmInstance) -> Unit,
    onDeleteVm: (VmInstance) -> Unit,
    onInstallApkForVm: (VmInstance, Uri) -> Unit,
    onOpenContainerExplorer: (VmInstance) -> Unit,
    onNavigateExplorer: (String) -> Unit,
    onNavigateExplorerUp: () -> Unit,
    onImportExplorerFile: (Uri) -> Unit,
    onDeleteExplorerEntry: (ContainerEntry) -> Unit,
    onDismissExplorer: () -> Unit,
    onOpenMindTheGapps: (VmInstance?) -> Unit,
    onSelectGappsVm: (VmInstance) -> Unit,
    onSelectGappsTarget: (MindTheGappsTarget) -> Unit,
    onDownloadAndModGapps: (downloadOnly: Boolean) -> Unit,
    onImportLocalGappsZip: (Uri) -> Unit,
    onDismissGappsSheet: () -> Unit
) {
    val romPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) onImportRomUri(uri)
    }

    var apkTargetVm by remember { mutableStateOf<VmInstance?>(null) }
    val apkPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        val vm = apkTargetVm
        apkTargetVm = null
        if (uri != null && vm != null) {
            onInstallApkForVm(vm, uri)
        }
    }

    val localGappsPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) onImportLocalGappsZip(uri)
    }

    val explorerImportPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) onImportExplorerFile(uri)
    }

    var pendingDeleteVm by remember { mutableStateOf<VmInstance?>(null) }

    pendingDeleteVm?.let { targetVm ->
        AlertDialog(
            onDismissRequest = { pendingDeleteVm = null },
            title = {
                Text(text = str(R.string.dialog_delete_title, targetVm.name))
            },
            text = {
                Text(text = str(R.string.dialog_delete_desc, "dataDir/HyperVM/vms/${targetVm.id}"))
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        pendingDeleteVm = null
                        onDeleteVm(targetVm)
                    }
                ) {
                    Text(
                        text = str(R.string.btn_delete_vm),
                        color = HyperRed,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            },
            dismissButton = {
                TextButton(onClick = { pendingDeleteVm = null }) {
                    Text(text = str(R.string.btn_cancel))
                }
            }
        )
    }

    if (gappsState.isVisible) {
        MindTheGappsCenterDialog(
            darkMode = darkMode,
            vms = vms,
            state = gappsState,
            onSelectVm = onSelectGappsVm,
            onSelectTarget = onSelectGappsTarget,
            onDownloadAndMod = { onDownloadAndModGapps(false) },
            onDownloadOnly = { onDownloadAndModGapps(true) },
            onPickLocalZip = {
                localGappsPicker.launch(arrayOf("application/zip", "application/octet-stream", "*/*"))
            },
            onDismiss = onDismissGappsSheet
        )
    }

    if (explorerState.isVisible) {
        ContainerFileExplorerDialog(
            darkMode = darkMode,
            state = explorerState,
            onNavigate = onNavigateExplorer,
            onNavigateUp = onNavigateExplorerUp,
            onPickImportFile = { explorerImportPicker.launch(arrayOf("*/*")) },
            onDeleteEntry = onDeleteExplorerEntry,
            onDismiss = onDismissExplorer
        )
    }

    Scaffold(
        containerColor = MaterialTheme.colorScheme.background
    ) { innerPadding ->
        Box(modifier = Modifier.fillMaxSize()) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(240.dp)
                    .background(
                        Brush.verticalGradient(
                            colors = listOf(
                                HyperBlue.copy(alpha = if (darkMode) 0.18f else 0.10f),
                                Color.Transparent
                            )
                        )
                    )
            )

            LazyColumn(
                modifier = Modifier
                    .fillMaxSize()
                    .statusBarsPadding()
                    .navigationBarsPadding()
                    .padding(innerPadding),
                contentPadding = PaddingValues(horizontal = 20.dp, vertical = 16.dp),
                verticalArrangement = Arrangement.spacedBy(16.dp)
            ) {
                // HyperOS Control Center Top Header
                item {
                    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(12.dp)
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(46.dp)
                                        .clip(RoundedCornerShape(15.dp))
                                        .background(HyperBlueGradient),
                                    contentAlignment = Alignment.Center
                                ) {
                                    Icon(
                                        imageVector = Icons.Rounded.PhoneAndroid,
                                        contentDescription = null,
                                        tint = Color.White,
                                        modifier = Modifier.size(24.dp)
                                    )
                                }
                                Column {
                                    Text(
                                        text = str(R.string.dashboard_title),
                                        style = MaterialTheme.typography.headlineMedium
                                    )
                                    Text(
                                        text = str(R.string.dashboard_subtitle),
                                        style = MaterialTheme.typography.bodyMedium,
                                        color = MaterialTheme.colorScheme.onSurfaceVariant
                                    )
                                }
                            }
                            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                Surface(
                                    shape = CircleShape,
                                    color = MaterialTheme.colorScheme.surface,
                                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline)
                                ) {
                                    IconButton(
                                        onClick = onToggleDarkMode,
                                        modifier = Modifier.size(42.dp)
                                    ) {
                                        Icon(
                                            imageVector = if (darkMode) Icons.Rounded.LightMode else Icons.Rounded.DarkMode,
                                            contentDescription = null,
                                            modifier = Modifier.size(20.dp)
                                        )
                                    }
                                }
                                Surface(
                                    shape = CircleShape,
                                    color = MaterialTheme.colorScheme.surface,
                                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline)
                                ) {
                                    IconButton(
                                        onClick = onOpenSettings,
                                        modifier = Modifier.size(42.dp)
                                    ) {
                                        Icon(
                                            imageVector = Icons.Rounded.Settings,
                                            contentDescription = null,
                                            modifier = Modifier.size(20.dp)
                                        )
                                    }
                                }
                            }
                        }

                        // Host runtime & Wi-Fi mode strip
                        Row(
                            modifier = Modifier.horizontalScroll(rememberScrollState()),
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            HyperTagBadge(
                                text = str(
                                    if (hostResources.hasRoot) R.string.host_mode_root else R.string.host_mode_compat
                                ),
                                color = if (hostResources.hasRoot) HyperGreen else HyperCyan,
                                showDot = true
                            )
                            HyperTagBadge(
                                text = str(
                                    if (hostResources.hasWifiConnected) R.string.host_wifi_on else R.string.host_wifi_off
                                ),
                                color = if (hostResources.hasWifiConnected) HyperGreen else HyperAmber,
                                showDot = true
                            )
                            HyperTagBadge(
                                text = str(R.string.vm_count_badge, vms.size),
                                color = HyperBlue
                            )
                        }
                    }
                }

                // Dual Telemetry Gauges
                item {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(12.dp)
                    ) {
                        TelemetryGaugeCard(
                            darkMode = darkMode,
                            icon = Icons.Rounded.Memory,
                            label = str(R.string.card_ram_label),
                            detail = str(
                                R.string.card_ram_detail,
                                hostResources.freeRamGb,
                                hostResources.totalRamGb
                            ),
                            usedFraction = 1f - (hostResources.freeRamGb / hostResources.totalRamGb.coerceAtLeast(1f)),
                            accentStart = HyperBlue,
                            accentEnd = HyperCyan,
                            modifier = Modifier.weight(1f)
                        )
                        TelemetryGaugeCard(
                            darkMode = darkMode,
                            icon = Icons.Rounded.Storage,
                            label = str(R.string.card_storage_label),
                            detail = str(
                                R.string.card_storage_detail,
                                hostResources.freeStorageGb,
                                hostResources.totalStorageGb
                            ),
                            usedFraction = 1f - (hostResources.freeStorageGb / hostResources.totalStorageGb.coerceAtLeast(1f)),
                            accentStart = HyperViolet,
                            accentEnd = HyperBlueSoft,
                            modifier = Modifier.weight(1f)
                        )
                    }
                }

                // MindTheGApps Center Card (3 bvN non-GApps builds -> auto download + mod straight into image)
                item {
                    HyperGlassCard(
                        darkMode = darkMode,
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(22.dp))
                            .clickable { onOpenMindTheGapps(null) },
                        borderColor = HyperCyan.copy(alpha = 0.4f)
                    ) {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(16.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(12.dp)
                        ) {
                            HyperIconBadge(
                                icon = Icons.Rounded.AutoAwesome,
                                tint = HyperCyan,
                                size = 44.dp,
                                iconSize = 22.dp,
                                cornerRadius = 14.dp
                            )
                            Column(
                                modifier = Modifier.weight(1f),
                                verticalArrangement = Arrangement.spacedBy(3.dp)
                            ) {
                                Text(
                                    text = str(R.string.gapps_banner_title),
                                    style = MaterialTheme.typography.titleMedium,
                                    fontWeight = FontWeight.SemiBold
                                )
                                Text(
                                    text = str(R.string.gapps_banner_desc),
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                    maxLines = 2,
                                    overflow = TextOverflow.Ellipsis
                                )
                            }
                            Surface(
                                shape = RoundedCornerShape(12.dp),
                                color = HyperCyan.copy(alpha = 0.16f)
                            ) {
                                Text(
                                    text = str(R.string.btn_gapps_center),
                                    style = MaterialTheme.typography.labelLarge,
                                    color = HyperCyan,
                                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 7.dp)
                                )
                            }
                        }
                    }
                }

                // Active ROM Import Progress Banner
                if (importState.isImporting) {
                    item {
                        HyperGlassCard(
                            darkMode = darkMode,
                            modifier = Modifier.fillMaxWidth(),
                            borderColor = HyperBlue.copy(alpha = 0.5f)
                        ) {
                            Column(
                                modifier = Modifier.padding(18.dp),
                                verticalArrangement = Arrangement.spacedBy(10.dp)
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Text(
                                        text = str(R.string.rom_extracting_status, importState.progressPercent),
                                        style = MaterialTheme.typography.titleMedium
                                    )
                                    HyperTagBadge(
                                        text = "${importState.progressPercent}%",
                                        color = HyperBlue
                                    )
                                }
                                LinearProgressIndicator(
                                    progress = { importState.progressPercent / 100f },
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .height(8.dp)
                                        .clip(CircleShape),
                                    color = HyperBlue,
                                    trackColor = MaterialTheme.colorScheme.surfaceVariant
                                )
                            }
                        }
                    }
                }

                // Virtual Spaces Header + Import Button
                item {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(top = 4.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            text = str(R.string.section_my_vms),
                            style = MaterialTheme.typography.titleLarge
                        )
                        Surface(
                            shape = RoundedCornerShape(14.dp),
                            color = HyperBlue.copy(alpha = 0.14f),
                            onClick = { romPicker.launch(arrayOf("*/*")) }
                        ) {
                            Row(
                                modifier = Modifier.padding(horizontal = 14.dp, vertical = 9.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(6.dp)
                            ) {
                                Icon(
                                    imageVector = Icons.Rounded.Add,
                                    contentDescription = null,
                                    tint = HyperBlue,
                                    modifier = Modifier.size(18.dp)
                                )
                                Text(
                                    text = str(R.string.btn_import_rom),
                                    style = MaterialTheme.typography.labelLarge,
                                    color = HyperBlue
                                )
                            }
                        }
                    }
                }

                if (vms.isEmpty()) {
                    item {
                        HyperGlassCard(darkMode = darkMode, modifier = Modifier.fillMaxWidth()) {
                            Column(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(28.dp),
                                horizontalAlignment = Alignment.CenterHorizontally,
                                verticalArrangement = Arrangement.spacedBy(12.dp)
                            ) {
                                HyperIconBadge(
                                    icon = Icons.Rounded.PhoneAndroid,
                                    tint = HyperBlue,
                                    size = 64.dp,
                                    iconSize = 32.dp,
                                    cornerRadius = 20.dp
                                )
                                Text(
                                    text = str(R.string.empty_vm_title),
                                    style = MaterialTheme.typography.titleLarge
                                )
                                Text(
                                    text = str(R.string.empty_vm_desc),
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                    textAlign = TextAlign.Center
                                )
                                Spacer(modifier = Modifier.height(4.dp))
                                HyperGradientButton(
                                    onClick = { romPicker.launch(arrayOf("*/*")) },
                                    height = 46.dp,
                                    cornerRadius = 15.dp
                                ) {
                                    Icon(
                                        imageVector = Icons.Rounded.Add,
                                        contentDescription = null,
                                        tint = Color.White,
                                        modifier = Modifier.size(18.dp)
                                    )
                                    Spacer(modifier = Modifier.width(6.dp))
                                    Text(
                                        text = str(R.string.btn_import_rom),
                                        style = MaterialTheme.typography.labelLarge,
                                        color = Color.White
                                    )
                                }
                            }
                        }
                    }
                } else {
                    items(vms, key = { it.id }) { vm ->
                        VmInstanceCard(
                            darkMode = darkMode,
                            vm = vm,
                            onStart = { onStartVm(vm) },
                            onClone = { onCloneVm(vm) },
                            onInstallApk = {
                                apkTargetVm = vm
                                apkPicker.launch(
                                    arrayOf(
                                        "application/vnd.android.package-archive",
                                        "application/octet-stream",
                                        "*/*"
                                    )
                                )
                            },
                            onModGapps = { onOpenMindTheGapps(vm) },
                            onOpenFiles = { onOpenContainerExplorer(vm) },
                            onDelete = { pendingDeleteVm = vm }
                        )
                    }
                }

                item { Spacer(modifier = Modifier.height(24.dp)) }
            }
        }
    }
}

@Composable
private fun TelemetryGaugeCard(
    darkMode: Boolean,
    icon: ImageVector,
    label: String,
    detail: String,
    usedFraction: Float,
    accentStart: Color,
    accentEnd: Color,
    modifier: Modifier = Modifier
) {
    val target = usedFraction.coerceIn(0.05f, 1f)
    val animatedSweep by animateFloatAsState(
        targetValue = target,
        animationSpec = tween(durationMillis = 650),
        label = "gauge_sweep"
    )
    val trackColor = MaterialTheme.colorScheme.surfaceVariant

    HyperGlassCard(darkMode = darkMode, modifier = modifier) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                HyperIconBadge(icon = icon, tint = accentStart, size = 34.dp, iconSize = 18.dp, cornerRadius = 11.dp)
                Text(
                    text = "${(animatedSweep * 100).toInt()}%",
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold,
                    color = accentStart
                )
            }

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(68.dp),
                contentAlignment = Alignment.Center
            ) {
                Canvas(modifier = Modifier.size(66.dp)) {
                    val stroke = Stroke(width = 8.dp.toPx(), cap = StrokeCap.Round)
                    drawArc(
                        color = trackColor,
                        startAngle = -215f,
                        sweepAngle = 250f,
                        useCenter = false,
                        style = stroke
                    )
                    drawArc(
                        brush = Brush.linearGradient(listOf(accentStart, accentEnd)),
                        startAngle = -215f,
                        sweepAngle = 250f * animatedSweep,
                        useCenter = false,
                        style = stroke
                    )
                }
            }

            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = label,
                    style = MaterialTheme.typography.titleMedium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = detail,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }
    }
}

@Composable
private fun VmInstanceCard(
    darkMode: Boolean,
    vm: VmInstance,
    onStart: () -> Unit,
    onClone: () -> Unit,
    onInstallApk: () -> Unit,
    onModGapps: () -> Unit,
    onOpenFiles: () -> Unit,
    onDelete: () -> Unit
) {
    HyperGlassCard(
        darkMode = darkMode,
        modifier = Modifier.fillMaxWidth(),
        borderColor = if (vm.isRunning) HyperGreen.copy(alpha = 0.5f) else null
    ) {
        Column(
            modifier = Modifier.padding(18.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(verticalAlignment = Alignment.Top) {
                Box(
                    modifier = Modifier
                        .size(50.dp)
                        .clip(RoundedCornerShape(16.dp))
                        .background(
                            Brush.linearGradient(
                                listOf(
                                    HyperBlue.copy(alpha = 0.22f),
                                    HyperCyan.copy(alpha = 0.16f)
                                )
                            )
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.PhoneAndroid,
                        contentDescription = null,
                        tint = HyperBlue,
                        modifier = Modifier.size(26.dp)
                    )
                }
                Spacer(modifier = Modifier.width(12.dp))
                Column(
                    modifier = Modifier.weight(1f),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Text(
                        text = vm.name,
                        style = MaterialTheme.typography.titleLarge,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    Row(
                        modifier = Modifier.horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        HyperTagBadge(text = vm.androidVersion, color = HyperBlueSoft)
                        HyperTagBadge(text = "${vm.sizeMb} MB", color = HyperCyan)
                        if (vm.hasGapps) {
                            HyperTagBadge(text = str(R.string.badge_gapps), color = HyperGreen)
                        } else {
                            HyperTagBadge(text = str(R.string.badge_non_gapps), color = HyperAmber)
                        }
                        if (vm.hasMagisk) {
                            HyperTagBadge(text = str(R.string.badge_magisk), color = HyperViolet)
                        }
                    }
                    Text(
                        text = "dataDir/HyperVM/vms/${vm.id}",
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                Spacer(modifier = Modifier.width(8.dp))
                HyperTagBadge(
                    text = str(if (vm.isRunning) R.string.vm_status_running else R.string.vm_status_stopped),
                    color = if (vm.isRunning) HyperGreen else HyperBlue,
                    showDot = true
                )
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                HyperGradientButton(
                    onClick = onStart,
                    modifier = Modifier.weight(1f),
                    height = 46.dp,
                    cornerRadius = 15.dp
                ) {
                    Icon(
                        imageVector = if (vm.isRunning) Icons.Rounded.Bolt else Icons.Rounded.PlayArrow,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(modifier = Modifier.width(6.dp))
                    Text(
                        text = str(if (vm.isRunning) R.string.btn_open_vm else R.string.btn_start_vm),
                        style = MaterialTheme.typography.labelLarge,
                        color = Color.White
                    )
                }
                OutlinedButton(
                    onClick = onClone,
                    modifier = Modifier.height(46.dp),
                    shape = RoundedCornerShape(15.dp),
                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline)
                ) {
                    Icon(
                        imageVector = Icons.Rounded.ContentCopy,
                        contentDescription = null,
                        modifier = Modifier.size(16.dp)
                    )
                    Spacer(modifier = Modifier.width(5.dp))
                    Text(str(R.string.btn_clone_vm))
                }
                Surface(
                    shape = RoundedCornerShape(15.dp),
                    color = HyperRed.copy(alpha = 0.12f),
                    onClick = onDelete,
                    modifier = Modifier.size(46.dp)
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(
                            imageVector = Icons.Rounded.DeleteOutline,
                            contentDescription = str(R.string.btn_delete_vm),
                            tint = HyperRed,
                            modifier = Modifier.size(20.dp)
                        )
                    }
                }
            }

            // Secondary VM tools: Install APK, Mod MindTheGApps, & Confined Container File Explorer
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Surface(
                    shape = RoundedCornerShape(13.dp),
                    color = HyperGreen.copy(alpha = 0.13f),
                    onClick = onInstallApk,
                    modifier = Modifier.weight(1f)
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.Center,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Android,
                            contentDescription = null,
                            tint = HyperGreen,
                            modifier = Modifier.size(15.dp)
                        )
                        Spacer(modifier = Modifier.width(5.dp))
                        Text(
                            text = str(R.string.btn_install_apk_vm),
                            style = MaterialTheme.typography.labelMedium,
                            color = HyperGreen,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }

                Surface(
                    shape = RoundedCornerShape(13.dp),
                    color = if (vm.hasGapps) HyperBlue.copy(alpha = 0.10f) else HyperCyan.copy(alpha = 0.16f),
                    onClick = onModGapps,
                    modifier = Modifier.weight(1f)
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.Center,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Icon(
                            imageVector = if (vm.hasGapps) Icons.Rounded.CheckCircle else Icons.Rounded.CloudDownload,
                            contentDescription = null,
                            tint = if (vm.hasGapps) HyperBlue else HyperCyan,
                            modifier = Modifier.size(15.dp)
                        )
                        Spacer(modifier = Modifier.width(5.dp))
                        Text(
                            text = str(R.string.btn_mod_gapps_vm),
                            style = MaterialTheme.typography.labelMedium,
                            color = if (vm.hasGapps) HyperBlue else HyperCyan,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }

                Surface(
                    shape = RoundedCornerShape(13.dp),
                    color = HyperViolet.copy(alpha = 0.14f),
                    onClick = onOpenFiles,
                    modifier = Modifier.weight(1f)
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.Center,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.FolderOpen,
                            contentDescription = null,
                            tint = HyperViolet,
                            modifier = Modifier.size(15.dp)
                        )
                        Spacer(modifier = Modifier.width(5.dp))
                        Text(
                            text = str(R.string.btn_files_vm),
                            style = MaterialTheme.typography.labelMedium,
                            color = HyperViolet,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun MindTheGappsCenterDialog(
    darkMode: Boolean,
    vms: List<VmInstance>,
    state: GappsModUiState,
    onSelectVm: (VmInstance) -> Unit,
    onSelectTarget: (MindTheGappsTarget) -> Unit,
    onDownloadAndMod: () -> Unit,
    onDownloadOnly: () -> Unit,
    onPickLocalZip: () -> Unit,
    onDismiss: () -> Unit
) {
    Dialog(onDismissRequest = { if (!state.isBusy) onDismiss() }) {
        HyperGlassCard(
            darkMode = darkMode,
            modifier = Modifier.fillMaxWidth(),
            borderColor = HyperCyan.copy(alpha = 0.5f)
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .verticalScroll(rememberScrollState())
                    .padding(20.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                        modifier = Modifier.weight(1f)
                    ) {
                        HyperIconBadge(
                            icon = Icons.Rounded.CloudDownload,
                            tint = HyperCyan,
                            size = 38.dp,
                            iconSize = 20.dp,
                            cornerRadius = 12.dp
                        )
                        Column {
                            Text(
                                text = str(R.string.gapps_sheet_title),
                                style = MaterialTheme.typography.titleLarge
                            )
                            Text(
                                text = str(R.string.gapps_sheet_sub),
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                    }
                    IconButton(onClick = onDismiss, enabled = !state.isBusy) {
                        Icon(Icons.Rounded.Close, contentDescription = null)
                    }
                }

                // Target VM chooser
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Text(
                        text = str(R.string.gapps_target_vm_label),
                        style = MaterialTheme.typography.titleMedium
                    )
                    if (vms.isEmpty()) {
                        Text(
                            text = str(R.string.gapps_need_vm_first),
                            style = MaterialTheme.typography.bodyMedium,
                            color = HyperAmber
                        )
                    } else {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .horizontalScroll(rememberScrollState()),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            vms.forEach { vm ->
                                val selected = state.targetVm?.id == vm.id
                                Surface(
                                    shape = RoundedCornerShape(12.dp),
                                    color = if (selected) HyperBlue else MaterialTheme.colorScheme.surfaceVariant,
                                    onClick = { if (!state.isBusy) onSelectVm(vm) }
                                ) {
                                    Text(
                                        text = "${vm.name} (${vm.androidVersion})",
                                        style = MaterialTheme.typography.labelLarge,
                                        color = if (selected) Color.White else MaterialTheme.colorScheme.onSurfaceVariant,
                                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp)
                                    )
                                }
                            }
                        }
                    }
                }

                // Exact MindTheGApps version selector (Android 9 / 11 / 12L bvN)
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Text(
                        text = str(R.string.gapps_version_label),
                        style = MaterialTheme.typography.titleMedium
                    )
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        MindTheGappsTarget.entries.forEach { target ->
                            val selected = state.selectedTarget == target
                            Surface(
                                shape = RoundedCornerShape(12.dp),
                                color = if (selected) HyperCyan else MaterialTheme.colorScheme.surfaceVariant,
                                onClick = { if (!state.isBusy) onSelectTarget(target) },
                                modifier = Modifier.weight(1f)
                            ) {
                                Column(
                                    modifier = Modifier.padding(vertical = 8.dp, horizontal = 6.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally
                                ) {
                                    Text(
                                        text = target.versionKey,
                                        style = MaterialTheme.typography.labelLarge,
                                        fontWeight = FontWeight.Bold,
                                        color = if (selected) Color.White else MaterialTheme.colorScheme.onSurface
                                    )
                                    Text(
                                        text = target.androidVersion,
                                        style = MaterialTheme.typography.labelSmall,
                                        color = if (selected) Color.White.copy(alpha = 0.9f) else MaterialTheme.colorScheme.onSurfaceVariant,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                            }
                        }
                    }
                }

                // Release & cache metadata box
                Surface(
                    shape = RoundedCornerShape(14.dp),
                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.6f),
                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline.copy(alpha = 0.5f)),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Column(
                        modifier = Modifier.padding(12.dp),
                        verticalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        Text(
                            text = state.selectedTarget.displayTitle,
                            style = MaterialTheme.typography.titleSmall,
                            fontWeight = FontWeight.SemiBold
                        )
                        if (state.releaseFileName.isNotBlank()) {
                            val sizeTag = if (state.releaseSizeMb > 0L) " (${state.releaseSizeMb} MB)" else ""
                            Text(
                                text = "${state.releaseFileName}$sizeTag",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                        if (state.cachedZipPath != null) {
                            HyperTagBadge(
                                text = str(R.string.gapps_cached_ready),
                                color = HyperGreen,
                                showDot = true
                            )
                        }
                    }
                }

                if (state.isBusy || state.statusText.isNotBlank()) {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        if (state.isBusy) {
                            LinearProgressIndicator(
                                progress = { (state.progressPercent / 100f).coerceIn(0.02f, 1f) },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(8.dp)
                                    .clip(CircleShape),
                                color = HyperCyan,
                                trackColor = MaterialTheme.colorScheme.surfaceVariant
                            )
                        }
                        if (state.statusText.isNotBlank()) {
                            Text(
                                text = state.statusText,
                                style = MaterialTheme.typography.bodySmall,
                                color = HyperCyan
                            )
                        }
                    }
                }

                if (!state.errorMessage.isNullOrBlank()) {
                    Text(
                        text = state.errorMessage,
                        style = MaterialTheme.typography.bodySmall,
                        color = HyperRed
                    )
                }

                HyperGradientButton(
                    onClick = onDownloadAndMod,
                    enabled = !state.isBusy && state.targetVm != null,
                    height = 46.dp,
                    cornerRadius = 15.dp,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(
                        imageVector = Icons.Rounded.AutoAwesome,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(modifier = Modifier.width(6.dp))
                    Text(
                        text = str(
                            if (state.cachedZipPath != null) R.string.gapps_btn_mod_cached
                            else R.string.gapps_btn_download_mod
                        ),
                        style = MaterialTheme.typography.labelLarge,
                        color = Color.White
                    )
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    OutlinedButton(
                        onClick = onDownloadOnly,
                        enabled = !state.isBusy,
                        modifier = Modifier
                            .weight(1f)
                            .height(44.dp),
                        shape = RoundedCornerShape(14.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.CloudDownload,
                            contentDescription = null,
                            modifier = Modifier.size(16.dp)
                        )
                        Spacer(modifier = Modifier.width(4.dp))
                        Text(
                            text = str(R.string.gapps_btn_download_only),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                    OutlinedButton(
                        onClick = onPickLocalZip,
                        enabled = !state.isBusy && state.targetVm != null,
                        modifier = Modifier
                            .weight(1f)
                            .height(44.dp),
                        shape = RoundedCornerShape(14.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.FolderOpen,
                            contentDescription = null,
                            modifier = Modifier.size(16.dp)
                        )
                        Spacer(modifier = Modifier.width(4.dp))
                        Text(
                            text = str(R.string.gapps_btn_pick_local),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun ContainerFileExplorerDialog(
    darkMode: Boolean,
    state: ContainerExplorerUiState,
    onNavigate: (String) -> Unit,
    onNavigateUp: () -> Unit,
    onPickImportFile: () -> Unit,
    onDeleteEntry: (ContainerEntry) -> Unit,
    onDismiss: () -> Unit
) {
    val vm = state.vm ?: return
    var pendingDelete by remember { mutableStateOf<ContainerEntry?>(null) }

    pendingDelete?.let { entry ->
        AlertDialog(
            onDismissRequest = { pendingDelete = null },
            title = { Text(text = str(R.string.explorer_delete_confirm_title, entry.name)) },
            text = { Text(text = str(R.string.explorer_delete_confirm_desc)) },
            confirmButton = {
                TextButton(
                    onClick = {
                        pendingDelete = null
                        onDeleteEntry(entry)
                    }
                ) {
                    Text(
                        text = str(R.string.btn_delete_vm),
                        color = HyperRed,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            },
            dismissButton = {
                TextButton(onClick = { pendingDelete = null }) {
                    Text(text = str(R.string.btn_cancel))
                }
            }
        )
    }

    Dialog(onDismissRequest = onDismiss) {
        HyperGlassCard(
            darkMode = darkMode,
            modifier = Modifier.fillMaxWidth(),
            borderColor = HyperViolet.copy(alpha = 0.5f)
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(18.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                        modifier = Modifier.weight(1f)
                    ) {
                        HyperIconBadge(
                            icon = Icons.Rounded.FolderOpen,
                            tint = HyperViolet,
                            size = 38.dp,
                            iconSize = 20.dp,
                            cornerRadius = 12.dp
                        )
                        Column {
                            Text(
                                text = "${str(R.string.explorer_title)} • ${vm.name}",
                                style = MaterialTheme.typography.titleMedium,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                            Text(
                                text = str(R.string.explorer_root_tag, vm.id),
                                style = MaterialTheme.typography.labelSmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                        }
                    }
                    IconButton(onClick = onDismiss) {
                        Icon(Icons.Rounded.Close, contentDescription = null)
                    }
                }

                // Current confined container path + Up / Add File actions
                Surface(
                    shape = RoundedCornerShape(12.dp),
                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.6f),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        if (state.currentRelPath.isNotEmpty()) {
                            Surface(
                                shape = RoundedCornerShape(10.dp),
                                color = HyperBlue.copy(alpha = 0.16f),
                                onClick = onNavigateUp
                            ) {
                                Row(
                                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 5.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                                ) {
                                    Icon(
                                        imageVector = Icons.Rounded.ArrowBack,
                                        contentDescription = null,
                                        tint = HyperBlue,
                                        modifier = Modifier.size(14.dp)
                                    )
                                    Text(
                                        text = str(R.string.explorer_btn_up),
                                        style = MaterialTheme.typography.labelMedium,
                                        color = HyperBlue
                                    )
                                }
                            }
                        }
                        Text(
                            text = if (state.currentRelPath.isEmpty()) "/" else "/${state.currentRelPath}",
                            style = MaterialTheme.typography.bodySmall,
                            fontWeight = FontWeight.Medium,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f)
                        )
                        Surface(
                            shape = RoundedCornerShape(10.dp),
                            color = HyperGreen.copy(alpha = 0.16f),
                            onClick = onPickImportFile
                        ) {
                            Row(
                                modifier = Modifier.padding(horizontal = 8.dp, vertical = 5.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(4.dp)
                            ) {
                                Icon(
                                    imageVector = Icons.Rounded.UploadFile,
                                    contentDescription = null,
                                    tint = HyperGreen,
                                    modifier = Modifier.size(14.dp)
                                )
                                Text(
                                    text = str(R.string.explorer_btn_add_file),
                                    style = MaterialTheme.typography.labelMedium,
                                    color = HyperGreen
                                )
                            }
                        }
                    }
                }

                if (!state.errorMessage.isNullOrBlank()) {
                    Text(
                        text = state.errorMessage,
                        style = MaterialTheme.typography.bodySmall,
                        color = HyperRed
                    )
                }

                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(320.dp)
                ) {
                    if (state.isLoading) {
                        CircularProgressIndicator(
                            modifier = Modifier.align(Alignment.Center),
                            color = HyperViolet
                        )
                    } else if (state.entries.isEmpty()) {
                        Text(
                            text = str(R.string.explorer_empty),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.align(Alignment.Center)
                        )
                    } else {
                        Column(
                            modifier = Modifier
                                .fillMaxSize()
                                .verticalScroll(rememberScrollState()),
                            verticalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            state.entries.forEach { entry ->
                                val icon = when {
                                    entry.isBlockedExternalLink -> Icons.Rounded.Lock
                                    entry.isSymlink -> Icons.Rounded.Link
                                    entry.isDirectory -> Icons.Rounded.Folder
                                    else -> Icons.Rounded.InsertDriveFile
                                }
                                val tint = when {
                                    entry.isBlockedExternalLink -> HyperAmber
                                    entry.isDirectory -> HyperBlue
                                    else -> HyperCyan
                                }
                                Surface(
                                    shape = RoundedCornerShape(12.dp),
                                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f),
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clip(RoundedCornerShape(12.dp))
                                        .clickable(enabled = entry.isDirectory && !entry.isBlockedExternalLink) {
                                            onNavigate(entry.relPath)
                                        }
                                ) {
                                    Row(
                                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 9.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        Icon(
                                            imageVector = icon,
                                            contentDescription = null,
                                            tint = tint,
                                            modifier = Modifier.size(20.dp)
                                        )
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(
                                                text = entry.name,
                                                style = MaterialTheme.typography.bodyMedium,
                                                fontWeight = FontWeight.Medium,
                                                maxLines = 1,
                                                overflow = TextOverflow.Ellipsis
                                            )
                                            val subtitle = when {
                                                entry.isBlockedExternalLink -> str(
                                                    R.string.explorer_symlink_blocked,
                                                    entry.symlinkTarget ?: "?"
                                                )
                                                entry.isSymlink && entry.symlinkTarget != null -> str(
                                                    R.string.explorer_symlink_internal,
                                                    entry.symlinkTarget
                                                )
                                                !entry.isDirectory -> formatEntrySize(entry.sizeBytes)
                                                else -> null
                                            }
                                            if (subtitle != null) {
                                                Text(
                                                    text = subtitle,
                                                    style = MaterialTheme.typography.labelSmall,
                                                    color = if (entry.isBlockedExternalLink) HyperAmber
                                                    else MaterialTheme.colorScheme.onSurfaceVariant,
                                                    maxLines = 1,
                                                    overflow = TextOverflow.Ellipsis
                                                )
                                            }
                                        }
                                        IconButton(
                                            onClick = { pendingDelete = entry },
                                            modifier = Modifier.size(32.dp)
                                        ) {
                                            Icon(
                                                imageVector = Icons.Rounded.DeleteOutline,
                                                contentDescription = str(R.string.btn_delete_vm),
                                                tint = HyperRed,
                                                modifier = Modifier.size(18.dp)
                                            )
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

private fun formatEntrySize(bytes: Long): String {
    if (bytes < 1024L) return "$bytes B"
    val kb = bytes / 1024.0
    if (kb < 1024.0) return String.format("%.1f KB", kb)
    val mb = kb / 1024.0
    return String.format("%.1f MB", mb)
}
