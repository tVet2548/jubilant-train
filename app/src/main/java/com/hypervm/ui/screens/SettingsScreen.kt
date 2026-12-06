package com.hypervm.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ArrowBack
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.hypervm.R
import com.hypervm.model.AppLanguage
import com.hypervm.model.VmResolution
import com.hypervm.model.VmSettings
import com.hypervm.ui.theme.HyperBlue
import com.hypervm.ui.theme.HyperGlassCard

@Composable
fun SettingsScreen(
    settings: VmSettings,
    onUpdateSettings: ((VmSettings) -> VmSettings) -> Unit,
    onBack: () -> Unit
) {
    Scaffold(containerColor = MaterialTheme.colorScheme.background) { innerPadding ->
        LazyColumn(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .padding(innerPadding),
            contentPadding = PaddingValues(20.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            item {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    IconButton(onClick = onBack) {
                        Icon(Icons.Rounded.ArrowBack, contentDescription = stringResource(R.string.btn_back))
                    }
                    Text(
                        text = stringResource(R.string.settings_title),
                        style = MaterialTheme.typography.headlineMedium
                    )
                }
            }

            // 1. UI & Language
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    title = stringResource(R.string.settings_group_ui)
                ) {
                    Text(stringResource(R.string.settings_language), style = MaterialTheme.typography.titleMedium)
                    Text(
                        stringResource(R.string.settings_language_desc),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        HyperChip(
                            selected = settings.language == AppLanguage.VI,
                            label = stringResource(R.string.lang_vietnamese),
                            onClick = { onUpdateSettings { it.copy(language = AppLanguage.VI) } }
                        )
                        HyperChip(
                            selected = settings.language == AppLanguage.EN,
                            label = stringResource(R.string.lang_english),
                            onClick = { onUpdateSettings { it.copy(language = AppLanguage.EN) } }
                        )
                    }

                    SettingsSwitchRow(
                        title = stringResource(R.string.settings_dark_mode),
                        desc = stringResource(R.string.settings_dark_mode_desc),
                        checked = settings.darkMode,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(darkMode = v) } }
                    )

                    Text(stringResource(R.string.settings_ball_opacity), style = MaterialTheme.typography.titleMedium)
                    Text(
                        stringResource(
                            R.string.settings_ball_opacity_desc,
                            (settings.floatingBallOpacity * 100).toInt()
                        ),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    Slider(
                        value = settings.floatingBallOpacity,
                        onValueChange = { v -> onUpdateSettings { it.copy(floatingBallOpacity = v) } },
                        valueRange = 0.25f..1.0f
                    )
                }
            }

            // 2. Hardware Power
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    title = stringResource(R.string.settings_group_hardware)
                ) {
                    Text(stringResource(R.string.settings_cpu_cores), style = MaterialTheme.typography.titleMedium)
                    Text(
                        stringResource(R.string.settings_cpu_cores_desc),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        listOf(2, 4, 8).forEach { cores ->
                            HyperChip(
                                selected = settings.cpuCores == cores,
                                label = "$cores CPU",
                                onClick = { onUpdateSettings { it.copy(cpuCores = cores) } }
                            )
                        }
                    }

                    Text(stringResource(R.string.settings_ram_limit), style = MaterialTheme.typography.titleMedium)
                    Text(
                        stringResource(R.string.settings_ram_limit_desc),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        listOf(1536 to "1.5 GB", 2048 to "2 GB", 3072 to "3 GB").forEach { (mb, label) ->
                            HyperChip(
                                selected = settings.ramMb == mb,
                                label = label,
                                onClick = { onUpdateSettings { it.copy(ramMb = mb) } }
                            )
                        }
                    }

                    SettingsSwitchRow(
                        title = stringResource(R.string.settings_anti_lag),
                        desc = stringResource(R.string.settings_anti_lag_desc),
                        checked = settings.antiLagSwap,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(antiLagSwap = v) } }
                    )
                }
            }

            // 3. Display & Smoothness
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    title = stringResource(R.string.settings_group_display)
                ) {
                    Text(stringResource(R.string.settings_resolution), style = MaterialTheme.typography.titleMedium)
                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        HyperChip(
                            selected = settings.resolution == VmResolution.HD_PLUS,
                            label = stringResource(R.string.settings_res_hd),
                            onClick = { onUpdateSettings { it.copy(resolution = VmResolution.HD_PLUS) } }
                        )
                        HyperChip(
                            selected = settings.resolution == VmResolution.QHD_PLUS,
                            label = stringResource(R.string.settings_res_2k),
                            onClick = { onUpdateSettings { it.copy(resolution = VmResolution.QHD_PLUS) } }
                        )
                    }

                    Text(stringResource(R.string.settings_fps), style = MaterialTheme.typography.titleMedium)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        HyperChip(
                            selected = settings.targetFps == 30,
                            label = stringResource(R.string.settings_fps_30),
                            onClick = { onUpdateSettings { it.copy(targetFps = 30) } }
                        )
                        HyperChip(
                            selected = settings.targetFps == 60,
                            label = stringResource(R.string.settings_fps_60),
                            onClick = { onUpdateSettings { it.copy(targetFps = 60) } }
                        )
                    }
                }
            }

            // 4. Privacy & Spoofing
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    title = stringResource(R.string.settings_group_privacy)
                ) {
                    SettingsSwitchRow(
                        title = stringResource(R.string.settings_vm_root),
                        desc = stringResource(R.string.settings_vm_root_desc),
                        checked = settings.guestRootEnabled,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(guestRootEnabled = v) } }
                    )

                    Text(stringResource(R.string.settings_spoof_model), style = MaterialTheme.typography.titleMedium)
                    Text(
                        stringResource(R.string.settings_spoof_model_desc),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    OutlinedTextField(
                        value = settings.spoofModel,
                        onValueChange = { v -> onUpdateSettings { it.copy(spoofModel = v) } },
                        singleLine = true,
                        shape = RoundedCornerShape(14.dp),
                        modifier = Modifier.fillMaxWidth()
                    )

                    SettingsSwitchRow(
                        title = stringResource(R.string.settings_share_camera),
                        desc = null,
                        checked = settings.shareCamera,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareCamera = v) } }
                    )
                    SettingsSwitchRow(
                        title = stringResource(R.string.settings_share_mic),
                        desc = null,
                        checked = settings.shareMic,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareMic = v) } }
                    )
                    SettingsSwitchRow(
                        title = stringResource(R.string.settings_share_gps),
                        desc = null,
                        checked = settings.shareGps,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareGps = v) } }
                    )
                    SettingsSwitchRow(
                        title = stringResource(R.string.settings_share_clipboard),
                        desc = stringResource(R.string.settings_share_clipboard_desc),
                        checked = settings.shareClipboard,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareClipboard = v) } }
                    )
                }
            }

            item { Spacer(modifier = Modifier.height(24.dp)) }
        }
    }
}

@Composable
private fun SettingsGroupCard(
    darkMode: Boolean,
    title: String,
    content: @Composable () -> Unit
) {
    HyperGlassCard(darkMode = darkMode, modifier = Modifier.fillMaxWidth()) {
        Column(
            modifier = Modifier.padding(18.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.titleLarge,
                color = HyperBlue
            )
            content()
        }
    }
}

@Composable
private fun SettingsSwitchRow(
    title: String,
    desc: String?,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(text = title, style = MaterialTheme.typography.titleMedium)
            if (desc != null) {
                Text(
                    text = desc,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
        Switch(checked = checked, onCheckedChange = onCheckedChange)
    }
}

@Composable
private fun HyperChip(
    selected: Boolean,
    label: String,
    onClick: () -> Unit
) {
    FilterChip(
        selected = selected,
        onClick = onClick,
        label = { Text(label) },
        shape = RoundedCornerShape(14.dp),
        colors = FilterChipDefaults.filterChipColors(
            selectedContainerColor = HyperBlue,
            selectedLabelColor = Color.White
        )
    )
}
