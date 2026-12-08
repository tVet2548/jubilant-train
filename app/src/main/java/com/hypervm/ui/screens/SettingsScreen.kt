package com.hypervm.ui.screens

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ArrowBack
import androidx.compose.material.icons.rounded.DisplaySettings
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Palette
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.dp
import com.hypervm.R
import com.hypervm.model.AppLanguage
import com.hypervm.model.VmResolution
import com.hypervm.model.VmSettings
import com.hypervm.ui.theme.HyperBlue
import com.hypervm.ui.theme.HyperCyan
import com.hypervm.ui.theme.HyperGlassCard
import com.hypervm.ui.theme.HyperGreen
import com.hypervm.ui.theme.HyperIconBadge
import com.hypervm.ui.theme.HyperSegmentedSelector
import com.hypervm.ui.theme.HyperViolet
import com.hypervm.ui.theme.str

@Composable
fun SettingsScreen(
    settings: VmSettings,
    onUpdateSettings: ((VmSettings) -> VmSettings) -> Unit,
    onBack: () -> Unit
) {
    val modelPresets = listOf("Xiaomi 14 Pro", "Pixel 8 Pro", "ROG Phone 8")

    Scaffold(containerColor = MaterialTheme.colorScheme.background) { innerPadding ->
        LazyColumn(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .navigationBarsPadding()
                .padding(innerPadding),
            contentPadding = PaddingValues(horizontal = 20.dp, vertical = 16.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            // Top Header
            item {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Surface(
                        shape = CircleShape,
                        color = MaterialTheme.colorScheme.surface,
                        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline)
                    ) {
                        IconButton(onClick = onBack, modifier = Modifier.size(42.dp)) {
                            Icon(Icons.Rounded.ArrowBack, contentDescription = str(R.string.btn_back))
                        }
                    }
                    Column {
                        Text(
                            text = str(R.string.settings_title),
                            style = MaterialTheme.typography.headlineMedium
                        )
                        Text(
                            text = str(R.string.settings_subtitle),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            }

            // 1. UI & Language
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    icon = Icons.Rounded.Palette,
                    accentColor = HyperBlue,
                    title = str(R.string.settings_group_ui)
                ) {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text(str(R.string.settings_language), style = MaterialTheme.typography.titleMedium)
                        Text(
                            str(R.string.settings_language_desc),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                        Spacer(modifier = Modifier.height(2.dp))
                        HyperSegmentedSelector(
                            options = listOf(
                                AppLanguage.VI to str(R.string.lang_vietnamese),
                                AppLanguage.EN to str(R.string.lang_english)
                            ),
                            selected = settings.language,
                            onSelect = { lang -> onUpdateSettings { it.copy(language = lang) } },
                            darkMode = settings.darkMode
                        )
                    }

                    SettingsDivider()

                    SettingsSwitchRow(
                        title = str(R.string.settings_dark_mode),
                        desc = str(R.string.settings_dark_mode_desc),
                        checked = settings.darkMode,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(darkMode = v) } }
                    )

                    SettingsDivider()

                    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        Text(str(R.string.settings_ball_opacity), style = MaterialTheme.typography.titleMedium)
                        Text(
                            str(
                                R.string.settings_ball_opacity_desc,
                                (settings.floatingBallOpacity * 100).toInt()
                            ),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                        Slider(
                            value = settings.floatingBallOpacity,
                            onValueChange = { v -> onUpdateSettings { it.copy(floatingBallOpacity = v) } },
                            valueRange = 0.25f..1.0f,
                            colors = SliderDefaults.colors(
                                thumbColor = HyperBlue,
                                activeTrackColor = HyperBlue
                            )
                        )
                    }
                }
            }

            // 2. Hardware Power
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    icon = Icons.Rounded.Memory,
                    accentColor = HyperCyan,
                    title = str(R.string.settings_group_hardware)
                ) {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text(str(R.string.settings_cpu_cores), style = MaterialTheme.typography.titleMedium)
                        Text(
                            str(R.string.settings_cpu_cores_desc),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                        Spacer(modifier = Modifier.height(2.dp))
                        HyperSegmentedSelector(
                            options = listOf(2 to "2 CPU", 4 to "4 CPU", 8 to "8 CPU"),
                            selected = settings.cpuCores,
                            onSelect = { cores -> onUpdateSettings { it.copy(cpuCores = cores) } },
                            darkMode = settings.darkMode
                        )
                    }

                    SettingsDivider()

                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text(str(R.string.settings_ram_limit), style = MaterialTheme.typography.titleMedium)
                        Text(
                            str(R.string.settings_ram_limit_desc),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                        Spacer(modifier = Modifier.height(2.dp))
                        HyperSegmentedSelector(
                            options = listOf(
                                1536 to "1.5 GB",
                                2048 to "2 GB",
                                3072 to "3 GB"
                            ),
                            selected = settings.ramMb,
                            onSelect = { mb -> onUpdateSettings { it.copy(ramMb = mb) } },
                            darkMode = settings.darkMode
                        )
                    }

                    SettingsDivider()

                    SettingsSwitchRow(
                        title = str(R.string.settings_anti_lag),
                        desc = str(R.string.settings_anti_lag_desc),
                        checked = settings.antiLagSwap,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(antiLagSwap = v) } }
                    )
                }
            }

            // 3. Display & Smoothness
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    icon = Icons.Rounded.DisplaySettings,
                    accentColor = HyperViolet,
                    title = str(R.string.settings_group_display)
                ) {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text(str(R.string.settings_resolution), style = MaterialTheme.typography.titleMedium)
                        HyperSegmentedSelector(
                            options = listOf(
                                VmResolution.HD_PLUS to str(R.string.settings_res_hd),
                                VmResolution.QHD_PLUS to str(R.string.settings_res_2k)
                            ),
                            selected = settings.resolution,
                            onSelect = { res -> onUpdateSettings { it.copy(resolution = res) } },
                            darkMode = settings.darkMode
                        )
                    }

                    SettingsDivider()

                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text(str(R.string.settings_fps), style = MaterialTheme.typography.titleMedium)
                        HyperSegmentedSelector(
                            options = listOf(
                                30 to str(R.string.settings_fps_30),
                                60 to str(R.string.settings_fps_60)
                            ),
                            selected = settings.targetFps,
                            onSelect = { fps -> onUpdateSettings { it.copy(targetFps = fps) } },
                            darkMode = settings.darkMode
                        )
                    }
                }
            }

            // 4. Privacy & Device Identity
            item {
                SettingsGroupCard(
                    darkMode = settings.darkMode,
                    icon = Icons.Rounded.Security,
                    accentColor = HyperGreen,
                    title = str(R.string.settings_group_privacy)
                ) {
                    SettingsSwitchRow(
                        title = str(R.string.settings_vm_root),
                        desc = str(R.string.settings_vm_root_desc),
                        checked = settings.guestRootEnabled,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(guestRootEnabled = v) } }
                    )

                    SettingsDivider()

                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(str(R.string.settings_spoof_model), style = MaterialTheme.typography.titleMedium)
                        Text(
                            str(R.string.settings_spoof_model_desc),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            modelPresets.forEach { preset ->
                                val active = settings.spoofModel == preset
                                Surface(
                                    shape = RoundedCornerShape(12.dp),
                                    color = if (active) HyperBlue else MaterialTheme.colorScheme.surfaceVariant,
                                    modifier = Modifier
                                        .weight(1f)
                                        .clip(RoundedCornerShape(12.dp))
                                        .clickable { onUpdateSettings { it.copy(spoofModel = preset) } }
                                ) {
                                    Box(
                                        modifier = Modifier.padding(vertical = 8.dp, horizontal = 6.dp),
                                        contentAlignment = Alignment.Center
                                    ) {
                                        Text(
                                            text = preset,
                                            style = MaterialTheme.typography.labelSmall,
                                            color = if (active) Color.White else MaterialTheme.colorScheme.onSurfaceVariant,
                                            maxLines = 1
                                        )
                                    }
                                }
                            }
                        }
                        OutlinedTextField(
                            value = settings.spoofModel,
                            onValueChange = { v -> onUpdateSettings { it.copy(spoofModel = v) } },
                            singleLine = true,
                            shape = RoundedCornerShape(15.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = HyperBlue,
                                unfocusedBorderColor = MaterialTheme.colorScheme.outline
                            ),
                            modifier = Modifier.fillMaxWidth()
                        )
                    }

                    SettingsDivider()

                    SettingsSwitchRow(
                        title = str(R.string.settings_share_wifi),
                        desc = str(R.string.settings_share_wifi_desc),
                        checked = settings.shareWifi,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareWifi = v) } }
                    )
                    SettingsSwitchRow(
                        title = str(R.string.settings_share_camera),
                        desc = null,
                        checked = settings.shareCamera,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareCamera = v) } }
                    )
                    SettingsSwitchRow(
                        title = str(R.string.settings_share_mic),
                        desc = null,
                        checked = settings.shareMic,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareMic = v) } }
                    )
                    SettingsSwitchRow(
                        title = str(R.string.settings_share_gps),
                        desc = null,
                        checked = settings.shareGps,
                        onCheckedChange = { v -> onUpdateSettings { it.copy(shareGps = v) } }
                    )
                    SettingsSwitchRow(
                        title = str(R.string.settings_share_clipboard),
                        desc = str(R.string.settings_share_clipboard_desc),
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
    icon: ImageVector,
    accentColor: Color,
    title: String,
    content: @Composable () -> Unit
) {
    HyperGlassCard(darkMode = darkMode, modifier = Modifier.fillMaxWidth()) {
        Column(
            modifier = Modifier.padding(18.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                HyperIconBadge(icon = icon, tint = accentColor, size = 34.dp, iconSize = 18.dp, cornerRadius = 11.dp)
                Text(
                    text = title,
                    style = MaterialTheme.typography.titleLarge,
                    color = accentColor
                )
            }
            content()
        }
    }
}

@Composable
private fun SettingsDivider() {
    HorizontalDivider(
        color = MaterialTheme.colorScheme.outline.copy(alpha = 0.45f),
        thickness = 0.8.dp
    )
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
            .padding(vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(
            modifier = Modifier.weight(1f),
            verticalArrangement = Arrangement.spacedBy(2.dp)
        ) {
            Text(text = title, style = MaterialTheme.typography.titleMedium)
            if (desc != null) {
                Text(
                    text = desc,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
        Spacer(modifier = Modifier.width(12.dp))
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = HyperBlue
            )
        )
    }
}
