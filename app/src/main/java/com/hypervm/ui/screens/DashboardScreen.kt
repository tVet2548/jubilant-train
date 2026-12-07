package com.hypervm.ui.screens

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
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
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.DarkMode
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.LightMode
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.PhoneAndroid
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Shield
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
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
import com.hypervm.R
import com.hypervm.model.HostResources
import com.hypervm.model.RomImportState
import com.hypervm.model.VmInstance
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
    onToggleDarkMode: () -> Unit,
    onOpenSettings: () -> Unit,
    onImportRomUri: (Uri) -> Unit,
    onStartVm: (VmInstance) -> Unit,
    onCloneVm: (VmInstance) -> Unit,
    onDeleteVm: (VmInstance) -> Unit
) {
    val romPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) onImportRomUri(uri)
    }

    Scaffold(
        containerColor = MaterialTheme.colorScheme.background
    ) { innerPadding ->
        Box(modifier = Modifier.fillMaxSize()) {
            // Subtle top ambient gradient glow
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

                        // Host runtime mode pill strip
                        Row(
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
                            onDelete = { onDeleteVm(vm) }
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
    onDelete: () -> Unit
) {
    HyperGlassCard(
        darkMode = darkMode,
        modifier = Modifier.fillMaxWidth(),
        borderColor = if (vm.isRunning) HyperGreen.copy(alpha = 0.5f) else null
    ) {
        Column(
            modifier = Modifier.padding(18.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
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
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        HyperTagBadge(text = vm.androidVersion, color = HyperBlueSoft)
                        HyperTagBadge(text = "${vm.sizeMb} MB", color = HyperCyan)
                        if (vm.hasGapps) {
                            HyperTagBadge(text = str(R.string.badge_gapps), color = HyperGreen)
                        }
                        if (vm.hasMagisk) {
                            HyperTagBadge(text = str(R.string.badge_magisk), color = HyperViolet)
                        }
                    }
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
        }
    }
}
